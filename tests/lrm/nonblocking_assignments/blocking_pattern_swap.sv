// 4.9.3: an assignment pattern that reads its own target sees only old values.
module top;
  int arr [0:1];

  initial begin
    arr[0] = 1;
    arr[1] = 2;
    arr = '{arr[1], arr[0]};
    $display("%0d %0d", arr[0], arr[1]);
  end
endmodule
