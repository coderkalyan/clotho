// 11.4.13: an unpacked array in the set stands for its elements, down to singular values.
module top;
  int queue [$] = '{3, 4, 5};
  int nested [2][2] = '{'{10, 11}, '{12, 13}};
  initial begin
    for (int i = 0; i < 7; i++)
      $display("queue %0d %b", i, i inside {1, 2, queue});
    $display("nested 13 %b", nested[1][1] inside {nested});
    $display("nested 14 %b", 14 inside {nested});
  end
endmodule
