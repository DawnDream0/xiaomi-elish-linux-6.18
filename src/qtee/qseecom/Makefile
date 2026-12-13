obj-m += elish_qseecom.o
elish_qseecom-y := client.o listener.o

# 仅将经过审核的清单及单个人脸 TA 的摘要编入试验模块，不从打包目录自动建立信任。
ifeq ($(ELISH_MIFACE),1)
miface_manifest := $(src)/miface.sha256
miface_ta := $(shell awk '$$2 ~ /^mitee\/ta\// {print $$1}' $(miface_manifest))
CFLAGS_client.o += -DMIFACE_TA_SHA256=\"$(miface_ta)\"
CFLAGS_client.o += -DMIFACE_LIST_SHA256=\"$(shell sha256sum $(miface_manifest) | cut -d' ' -f1)\"
endif
