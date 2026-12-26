package viper.fx;

interface IViperControl {
    void dispatchParam(int param, in byte[] payload);
    @nullable DriverStatus getStatus();

    parcelable DriverStatus {
        boolean enabled;
        int sampleRate;
        long processedFrames;
        int kernelId;
        int versionCode;
        String versionName;
        String arch;
    }
}
