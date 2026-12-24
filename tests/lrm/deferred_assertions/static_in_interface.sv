// 16.4.3, A.1.6: a module_common_item can stand in an interface as well.
interface pair;
  bit a, b;
  a1: assert #0 (a == b) else $display("a=%0d b=%0d", a, b);
endinterface
module top;
  pair p();
  initial begin
    #1 p.a = 1;
    #1 $finish;
  end
endmodule
