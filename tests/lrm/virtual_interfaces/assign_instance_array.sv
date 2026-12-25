// A whole instance array can be assigned to an array of handles, from left to
// left whatever the ranges.
interface bus;
  int x = 0;
endinterface

module top;
  bus arr[3:0] ();
  virtual bus v[4];

  initial begin
    v = arr;
    for (int i = 0; i < 4; i++) v[i].x = i + 1;
    $display("%0d %0d %0d %0d", arr[3].x, arr[2].x, arr[1].x, arr[0].x);
  end
endmodule
