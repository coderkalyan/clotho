// 11.4.5: === compares x in elements as a value.
module top;
  logic [3:0] a[int], b[int], c[int];
  initial begin
    a[1] = 4'bxxxx;
    b[1] = 4'b0000;
    c[1] = 4'bxxxx;
    $display("x and 0 %b", a === b);
    $display("x and x %b", a === c);
  end
endmodule
