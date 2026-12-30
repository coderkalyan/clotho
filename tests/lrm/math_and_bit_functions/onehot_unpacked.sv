// 20.9: $onehot and $onehot0 look at the whole unpacked array, not at each element.
module top;
  logic [3:0] arr [2] = '{4'b0001, 4'b0010};
  initial begin
    $display("one in each element %b %b", $onehot(arr), $onehot0(arr));
    arr[1] = 4'b0000;
    $display("one in all %b %b", $onehot(arr), $onehot0(arr));
  end
endmodule
