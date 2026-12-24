// 6.20.2: selects use the declared range, which an override keeps, or [size-1:0] when there is none.
module m;
  parameter U = 8'hA5;
  parameter [4:11] A = 8'hC3;
  parameter B = A;
  task show();
    $display("literal %b %h %h", U[0], U[7:4], U[2 +: 4]);
    $display("declared %b %b %h %h", A[4], A[8], A[4:7], A[8 +: 4]);
    $display("from a range %b %h", B[0], B[7:4]);
  endtask
endmodule
module top;
  m u0();
  m #(.A(8'h3C)) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
