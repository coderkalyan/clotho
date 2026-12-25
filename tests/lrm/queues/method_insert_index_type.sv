// 7.10.2.2: the index argument is of type integer, so only 32 bits of a wider
// actual remain, as in an assignment (10.7).
module top;
  int q[$] = {10, 20};

  initial begin
    q.insert(64'h1_0000_0001, 15);
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  end
endmodule
