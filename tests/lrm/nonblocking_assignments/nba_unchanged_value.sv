// 4.3, 9.4.2: only an update that changes a variable is an event for its waiters,
// judged for each element and against the value held when the update is performed.
module top;
  logic a = 1'b0;
  int arr [0:1] = '{1, 2};
  int changes = 0;
  int changes0 = 0;
  int changes1 = 0;

  always @(a) changes = changes + 1;
  always @(arr[0]) changes0 = changes0 + 1;
  always @(arr[1]) changes1 = changes1 + 1;

  initial begin
    #1 a <= 1'b0;
    #1 $display("same value %0d", changes);
    a <= 1'b1;
    a = 1'b1;
    #1 $display("already written %0d", changes);
    arr <= '{1, 3};
    #1 $display("array elements %0d %0d", changes0, changes1);
  end
endmodule
