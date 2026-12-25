// 7.2.2, 6.21: a static variable of a function gets the default member values
// once, not at each call.
module t;
  typedef struct {
    int n = 10;
    int k;
  } st;

  function automatic int next_n();
    static st v;
    v.n++;
    v.k++;
    return v.n * 100 + v.k;
  endfunction

  initial begin
    $display("%0d", next_n());
    $display("%0d", next_n());
  end
endmodule
