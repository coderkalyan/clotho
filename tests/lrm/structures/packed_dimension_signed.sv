// 7.2.1, 7.4.1: in a packed array of signed packed structures each element is
// signed; the array as a whole was not declared signed, so it is not.
module t;
  struct packed signed {
    logic [3:0] n;
  } [1:0] v;
  int i;

  initial begin
    v = 8'hF5;
    i = v;
    $display("whole %0d", i);
    i = v[1];
    $display("element %0d", i);
  end
endmodule
