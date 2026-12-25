// 7.10.2.7: push_back() takes one item of the element type. A queue of int is not
// an int, and is not appended element by element.
module top;
  int q[$] = {1, 2};
  int p[$] = {3, 4};

  initial begin
    q.push_back(p);
    $display("%0d", q.size());
  end
endmodule
