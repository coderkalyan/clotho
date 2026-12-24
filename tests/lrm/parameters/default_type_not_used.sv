// 23.10.3: with T overridden, the default of p is not evaluated with the default type of T.
class C;
endclass
module M #(type T = C, T p = 4,
           type T2, T2 p2 = 4) ();
  task show();
    $display("%0d %0d", p, p2);
  endtask
endmodule
module top;
  M #(.T(int), .T2(byte)) u();
  initial u.show();
endmodule
