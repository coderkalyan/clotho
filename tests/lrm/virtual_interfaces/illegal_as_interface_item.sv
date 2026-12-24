interface bus;
  logic x = 0;
endinterface

interface holder;
  virtual bus v;
endinterface

module top;
  holder h();
endmodule
