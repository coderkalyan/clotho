// 7.2.2, 6.21: an automatic variable gets the default member values each time
// its scope is entered, whether a function or a block in a loop.
module t;
  typedef struct {
    int n = 10;
    int k;
  } st;

  function automatic int next_n();
    st v;
    v.n++;
    v.k++;
    return v.n * 100 + v.k;
  endfunction

  initial begin
    $display("first call %0d", next_n());
    $display("second call %0d", next_n());
    for (int i = 0; i < 2; i++) begin
      automatic st v;
      v.n++;
      $display("loop pass %0d: %0d", i, v.n);
    end
  end
endmodule
