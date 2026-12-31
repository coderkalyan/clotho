// An element that a random index picks from an array that is not there, or from a row past the
// end, is missing: the soft constraint is discarded, and the index stays free (18.5.13;
// docs/lrm/989.md).
module t;
  class H;
    bit [7:0] m[2] = '{3, 4};
  endclass
  class Row;
    rand bit [7:0] x;
    rand bit r;
    bit [7:0] m[2][2];
    int k = 5;
    constraint c { soft x == 2; soft x == m[k][r]; }
  endclass
  class Handle;
    rand bit [7:0] x;
    rand bit r;
    H h;
    constraint c { soft x == 2; soft x == h.m[r]; }
  endclass

  initial begin
    Row row = new;
    Handle handle = new;
    int ok = 0;
    bit [3:0] seen = '0;
    repeat (100) begin
      ok += row.randomize() && row.x == 2;
      ok += handle.randomize() && handle.x == 2;
      seen[{row.r, handle.r}] = 1;
    end
    $display("%0d %b", ok, seen);
  end
endmodule
