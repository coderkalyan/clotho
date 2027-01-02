// 10.6.2: a package variable assigned continuously by one module and procedurally by
// another.
package p;
  logic [1:0] v;
endpackage

module driver;
  logic a = 1'b0;
  assign p::v[0] = a;
endmodule

module top;
  driver u();
  initial begin
    p::v[1] = 1'b1;
    force p::v = 2'b01; // illegal
  end
endmodule
