// An array can be an argument of std::randomize(). All its elements are random, and foreach
// constrains each of them (18.4, 18.5.7.1, 18.12).
module t;
  bit [15:0] arr[3] = '{1, 2, 3};
  int step = 100;
  int ret;

  initial begin
    ret = std::randomize(arr) with { foreach (arr[i]) arr[i] == step * i + 5; };
    $display("returned %0d: %0d %0d %0d", ret, arr[0], arr[1], arr[2]);
  end
endmodule
