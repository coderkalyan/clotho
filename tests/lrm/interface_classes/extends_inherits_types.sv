interface class IntfA #(type T1 = logic);
  typedef T1 [1:0] T2;
  parameter int W = 2 * $bits(T1);
  pure virtual function T2 funcA();
endclass

interface class IntfB #(type T = bit) extends IntfA#(T);
  localparam int X = W + 1;
  pure virtual function T2 funcB();
endclass

class C implements IntfB#(bit [3:0]);
  virtual function IntfB#(bit [3:0])::T2 funcA();
    return 8'ha5;
  endfunction
  virtual function IntfB#(bit [3:0])::T2 funcB();
    return 8'h3c;
  endfunction
endclass

module top;
  C c;
  IntfB#(bit [3:0]) h;
  initial begin
    c = new;
    h = c;
    $display("%h %h", h.funcA(), h.funcB());
    $display("bits=%0d W=%0d X=%0d", $bits(IntfB#(bit [3:0])::T2),
             IntfB#(bit [3:0])::W, IntfB#(bit [3:0])::X);
  end
endmodule
