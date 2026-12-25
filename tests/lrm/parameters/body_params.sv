// 6.20.1: a body parameter is local when there is a port list, even an empty one, else overridable.
module with_list #(A = 1);
  parameter B = A + 1;
endmodule
module empty_list #();
  parameter B = 2;
endmodule
module no_list;
  parameter B = 2;
endmodule
module top;
  with_list #(5) u1();
  empty_list #() u2();
  no_list #(3) u3();
  initial begin
    $display("%0d %0d", u1.A, u1.B);
    $display("%0d", u2.B);
    $display("%0d", u3.B);
  end
endmodule
