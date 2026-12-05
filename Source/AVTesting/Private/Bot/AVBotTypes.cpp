// American Vice - P17 Jugador bot: serializacion de resultados.

#include "Bot/AVBotTypes.h"
#include "Serialization/JsonWriter.h"
#include "Policies/PrettyJsonPrintPolicy.h"

FString FAVBotRunResult::ToJsonString() const
{
	FString Out;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("sequence"), *SequenceName);
	Writer->WriteValue(TEXT("success"), bSuccess);
	Writer->WriteValue(TEXT("finished"), bFinished);
	Writer->WriteValue(TEXT("totalSeconds"), static_cast<double>(TotalSeconds));
	Writer->WriteValue(TEXT("failureReason"), *FailureReason);

	int32 NumPassed = 0;
	for (const FAVBotStepResult& Step : Steps)
	{
		NumPassed += Step.bSuccess ? 1 : 0;
	}
	Writer->WriteValue(TEXT("stepsRun"), Steps.Num());
	Writer->WriteValue(TEXT("stepsPassed"), NumPassed);

	Writer->WriteArrayStart(TEXT("steps"));
	for (const FAVBotStepResult& Step : Steps)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("index"), Step.StepIndex);
		Writer->WriteValue(TEXT("name"), *Step.StepName);
		Writer->WriteValue(TEXT("success"), Step.bSuccess);
		Writer->WriteValue(TEXT("seconds"), static_cast<double>(Step.DurationSeconds));
		Writer->WriteValue(TEXT("message"), *Step.Message);
		Writer->WriteObjectEnd();
	}
	Writer->WriteArrayEnd();

	Writer->WriteObjectEnd();
	Writer->Close();
	return Out;
}
