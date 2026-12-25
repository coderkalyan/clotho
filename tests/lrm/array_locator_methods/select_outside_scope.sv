// A select after the with clause is outside the iterator's scope: x there is the variable (7.12).
module top;
  int x = 0;
  int q[$] = '{6, 1};
  initial $display("%0d", q.find_first(x) with (x > 5)[x]);
endmodule
