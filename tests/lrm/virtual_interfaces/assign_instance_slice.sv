// A slice of an instance array can be assigned to an array of handles.
interface bus;
  int x = 0;
endinterface

module top;
  bus arr[3:0] ();
  virtual bus v[2];

  initial begin
    v = arr[2:1];
    v[0].x = 1;
    v[1].x = 2;
    $display("%0d %0d %0d %0d", arr[3].x, arr[2].x, arr[1].x, arr[0].x);
  end
endmodule
