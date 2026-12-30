// 10.10, 10.4.2: a nonblocking assignment of a concatenation reads its items now and writes the array or slice later.
module top;
  byte a [2] = '{8'h11, 8'h22};
  byte b [4] = '{8'h30, 8'h31, 8'h32, 8'h33};
  initial begin
    a <= {a[1], a[0]};
    b[1:2] <= {b[2], b[1]};
    $display("before %h %h, %h %h %h %h", a[0], a[1], b[0], b[1], b[2], b[3]);
    #1 $display("after %h %h, %h %h %h %h", a[0], a[1], b[0], b[1], b[2], b[3]);
  end
endmodule
