// A.8.5, 10.9: an assignment pattern is a legal nonblocking target; its items take
// the source elements from left to right.
module top;
  logic [3:0] a, b;
  logic [3:0] arr [0:1];

  initial begin
    a = 4'h0;
    b = 4'h0;
    arr[0] = 4'h1;
    arr[1] = 4'h2;
    '{a, b} <= arr;
    $display("before a=%h b=%h", a, b);
    #1 $display("after a=%h b=%h", a, b);
  end
endmodule
