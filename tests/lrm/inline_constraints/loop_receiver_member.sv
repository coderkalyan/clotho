// `always @*` waits on what an inline block reads through a handle, also where a loop of the
// block selects the handle (9.4.2.2, 18.7).
module t;
  class C;
    rand bit [7:0] x;
    bit [7:0] lim;
  endclass
  C c, arr[2];
  bit [7:0] y;
  initial forever @* begin
    for (int k = 0; k < 2; k++) void'(c.randomize() with { x == arr[k].lim; });
    y = c.x;
  end
  initial begin
    c = new;
    arr[0] = new;
    arr[1] = new;
    #1 arr[1].lim = 1;
    #1 arr[1].lim = 9;
    #1 $display("%0d", y);
    $finish;
  end
endmodule
