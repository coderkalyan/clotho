// A method call on the result follows the call itself if there is no with clause (7.12).
module top;
  string a[3] = '{"a", "b", "a"};
  int n;
  initial begin
    n = a.unique().size();
    $display("size %0d", n);
  end
endmodule
