// A virtual interface whose parameters no instance has is legal, and stays null.
interface bus #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

module top;
  bus #(16) b();
  virtual bus #(35) v;

  initial begin
    if (v != null) v.d = 35'h7_0000_0000;
    $display("%b", v == null);
  end
endmodule
