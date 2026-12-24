// %p prints a null virtual interface as the word null.
interface bus;
  int x = 0;
endinterface

module top;
  bus b();
  virtual bus v;

  initial $display("[%p]", v);
endmodule
