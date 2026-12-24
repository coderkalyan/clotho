// 11.4.13: a queue of fixed-size arrays is traversed down to its singular values.
module top;
  int i;
  int int_queue_of_arrays [$][2] = '{'{1, 2}, '{3, 4}};
  bit hit, miss;
  initial begin
    i = 3; hit = i inside {int_queue_of_arrays};
    i = 5; miss = i inside {int_queue_of_arrays};
    $display("queue of arrays %b %b", hit, miss);
  end
endmodule
