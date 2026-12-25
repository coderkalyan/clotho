// 20.6.2, 20.7: a dynamic array argument reports the state of each call.
module top;
  int four[];
  int none[];
  function automatic void show(int d[]);
    $display("size %0d right %0d bits %0d", $size(d), $right(d), $bits(d));
  endfunction
  initial begin
    four = new[4];
    show(four);
    show(none);
  end
endmodule
