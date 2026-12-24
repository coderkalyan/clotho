// 11.4.13: 1'b1 if any member matches, else 1'b0; members may repeat and overlap.
module top;
  int a = 5;
  int b = 5;
  int c = 9;
  initial begin
    $display("first %b", a inside {b, c});
    $display("last %b", a inside {c, b});
    $display("none %b", a inside {c, 6});
    $display("repeated %b", a inside {5, 5});
    $display("overlapping %b", a inside {5, [1:9]});
  end
endmodule
