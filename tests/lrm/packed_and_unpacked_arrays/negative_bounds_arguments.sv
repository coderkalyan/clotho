// 7.7, 7.4.2: a formal declared [-1:1] and an actual declared [0:2] correspond from left to
// right, on the way in and on the way out.
module top;
  int b [0:2] = '{7, 8, 9};

  function automatic int first(int arr [-1:1]);
    return arr[-1];
  endfunction

  task automatic fill(output int arr [-1:1]);
    arr[-1] = 100;
    arr[0] = 200;
    arr[1] = 300;
  endtask

  initial begin
    $display("input %0d", first(b));
    fill(b);
    $display("output %0d %0d %0d", b[0], b[1], b[2]);
  end
endmodule
