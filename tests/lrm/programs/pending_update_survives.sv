// 24.3, 24.7, 4.9.4: the end of a program and $exit terminate threads. A
// nonblocking update that is already scheduled still takes place.
module top;
  logic a = 0, b = 0;
  p1 u1();
  p2 u2();
  p3 u3();
endmodule

program p1;
  initial top.a <= #5 1;
endprogram

program p2;
  initial begin
    top.b <= #5 1;
    $exit();
  end
endprogram

program p3;
  initial begin
    #10 $display("after the end a=%b", top.a);
    $display("after $exit b=%b", top.b);
  end
endprogram
