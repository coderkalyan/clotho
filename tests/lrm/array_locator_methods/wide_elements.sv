// Elements and conditions wider than a machine word are used in full (7.12.1).
module top;
  bit [99:0] q[$] = '{100'd7, {20'd1, 80'd5}, 100'd9};
  bit [99:0] u[$] = '{100'd5, {20'd1, 80'd5}};
  bit [99:0] r[$];
  initial begin
    r = q.min();
    $display("min %h", r[0]);
    r = q.max();
    $display("max %h", r[0]);
    r = u.unique();
    $display("unique %0d", r.size());
    r = q.find(x) with (x & {20'hFFFFF, 80'd0});
    $display("find %0d", r.size());
  end
endmodule
