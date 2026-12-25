// A returned index of a non-associative array is an int, hence signed (7.12.1).
module top;
  int q[$] = '{5, 6};
  initial $display("%0d", q.find_first_index(x) with (x == 5)[0] - 1);
endmodule
