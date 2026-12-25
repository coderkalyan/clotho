// 7.5.1, 7.5.2: new[] on a subarray at each level sizes that subarray only.
module test;
  int arr[2][][];
  initial begin
    arr[0] = new[4];
    arr[0][0] = new[2];
    arr[0][3] = new[1];
    arr[0][3][0] = 5;
    $display("%0d %0d", arr[0].size(), arr[1].size());
    $display("%0d %0d %0d", arr[0][0].size(), arr[0][1].size(), arr[0][3].size());
    $display("%0d %0d", arr[0][0][0], arr[0][3][0]);
  end
endmodule
