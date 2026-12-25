// 7.8.6, Table 7-1: a nonexistent struct entry reads as its members' initial
// assignments, and the table's value for a member that has none.
module top;
  typedef struct {
    int x = 7;
    logic [3:0] y;
  } st_t;
  st_t a[int];
  st_t v;
  initial begin
    v = '{1, 4'd2};
    v = a[1];
    $display("%0d %b", v.x, v.y);
    $display("num %0d", a.num());
  end
endmodule
