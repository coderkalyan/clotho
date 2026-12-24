// 7.10.1: element $+1 can be written but not read; reading it gives the value of a
// nonexistent element and does not append one.
module top;
  integer q[$] = {1, 2};

  initial begin
    $display("read %0d", q[$+1]);
    $display("size %0d", q.size());
  end
endmodule
