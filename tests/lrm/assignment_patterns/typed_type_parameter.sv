// 10.9, Syntax 10-5: a type parameter can prefix a pattern and stands for its override.
typedef int triple_t [3];

module child #(parameter type T);
  T v;
  initial begin
    v = T'{4, 5, 6};
    $display("%0d %0d %0d", v[0], v[1], v[2]);
  end
endmodule

module top;
  child #(.T(triple_t)) c ();
endmodule
