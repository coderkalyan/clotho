// 13.5.2, 7.4.5, Table 7-1: a nonexistent element of a dynamic array or queue passed by
// reference is a detached variable that starts with the value a read gives (ruling Q8 in
// containers.md). The array does not change.
module top;
  typedef struct {
    integer x;
    integer y;
  } s_t;
  integer d [];
  s_t sd [];
  s_t sq [$];
  integer i;

  task automatic bump(ref integer r);
    $write("integer starts %0d", r);
    r = 77;
    $display(" then %0d", r);
  endtask

  task automatic bump_struct(ref s_t r);
    $write("struct starts %0d %0d", r.x, r.y);
    r.x = 77;
    $display(" then %0d %0d", r.x, r.y);
  endtask

  initial begin
    d = '{20, 21};
    sd = '{'{5, 6}};
    sq = '{'{7, 8}};
    i = 7;
    repeat (2) begin
      bump(d[i]);
      bump_struct(sd[i]);
      bump_struct(sq[i]);
      i = 'x;
    end
    $display("integers %0d: %0d %0d", d.size(), d[0], d[1]);
    $display("dynamic array %0d: %0d %0d", sd.size(), sd[0].x, sd[0].y);
    $display("queue %0d: %0d %0d", sq.size(), sq[0].x, sq[0].y);
  end
endmodule
