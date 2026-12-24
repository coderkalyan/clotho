class Box;
  int pre = 7;
  int m [5:2] = '{15, 14, 13, 12};
  int post = 8;
endclass

module top;
  int at [5] = '{1, 6, 255, 1000000, -1000000};
  int k;
  Box b;

  function automatic void in_function(int i);
    int pre;
    int m [5:2];
    int post;
    pre = 7;
    m = '{15, 14, 13, 12};
    post = 8;
    m[i] = 99;
    $display("automatic %0d: %0d, %0d, %0d %0d %0d %0d, %0d", i, m[i],
             pre, m[5], m[4], m[3], m[2], post);
  endfunction

  initial begin
    b = new;
    for (k = 0; k < 5; k++) begin
      b.m[at[k]] = 99;
      $display("class %0d: %0d, %0d, %0d %0d %0d %0d, %0d", at[k], b.m[at[k]],
               b.pre, b.m[5], b.m[4], b.m[3], b.m[2], b.post);
    end
    for (k = 0; k < 5; k++) in_function(at[k]);
  end
endmodule
