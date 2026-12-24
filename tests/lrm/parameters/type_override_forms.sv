// 6.20.3, 23.3.2: a type parameter takes any data type: with a range, from a package, a typedef, type().
package p;
  typedef logic [2:0] t3;
endpackage
module m #(type T = int);
  task show();
    $display("%0d", $bits(T));
  endtask
endmodule
module top;
  typedef byte bytes5_t [5];
  logic [11:0] v;
  m u0();
  m #(logic [6:0]) u1();
  m #(p::t3) u2();
  m #(bytes5_t) u3();
  m #(type(v)) u4();
  m #(.T(logic [8:0])) u5();
  initial begin
    u0.show();
    u1.show();
    u2.show();
    u3.show();
    u4.show();
    u5.show();
  end
endmodule
