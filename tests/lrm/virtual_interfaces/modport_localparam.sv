// What a modport cannot list remains accessible through a handle with one.
interface bus;
  localparam int L = 5;
  int x = 0;
  modport mon (input x);
endinterface

module top;
  bus b();
  virtual bus.mon m;

  initial begin
    m = b;
    $display("%0d", m.L);
  end
endmodule
