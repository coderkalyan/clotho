// 7.4.5: new[] assigned to a subarray that does not exist is a write with an invalid
// index and does nothing. An example in 7.5.1 calls it illegal; that it is not an error
// is ruling D3.
module test;
  int arr[2][][];
  int m[][];
  int i;
  logic [3:0] ix;
  initial begin
    i = 0;
    arr[1][i] = new[2];
    $display("empty %0d", arr[1].size());
    m = new[2];
    m[0] = new[1];
    i = 2;
    m[i] = new[4];
    $display("past %0d: %0d %0d", m.size(), m[0].size(), m[1].size());
    ix = 4'b000x;
    m[ix] = new[4];
    $display("x %0d: %0d %0d", m.size(), m[0].size(), m[1].size());
  end
endmodule
