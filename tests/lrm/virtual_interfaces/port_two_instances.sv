// Each instance of a module takes the handle from its own interface port.
interface bus;
  int x = 0;
endinterface

module user (bus p, input logic [7:0] d);
  virtual bus v;

  initial begin
    v = p;
    #1 v.x = d;
  end
endmodule

module top;
  bus a();
  bus b();
  user ua(a, 8'd1);
  user ub(b, 8'd2);

  initial #2 $display("%0d %0d", a.x, b.x);
endmodule
