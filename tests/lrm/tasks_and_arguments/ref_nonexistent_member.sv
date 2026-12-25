// 13.5.2, 7.4.5, Table 7-1: a member of a nonexistent element of a dynamic array or queue
// passed by reference starts with the value a read gives, and a write through the
// reference does not reach the array (from ruling Q8 in containers.md).
module top;
  typedef struct {
    integer x;
    integer y;
  } s_t;
  s_t sd [];
  s_t sq [$];
  integer i;

  task automatic bump(ref integer r);
    $display("starts %0d", r);
    r = 77;
  endtask

  initial begin
    sd = '{'{5, 6}};
    sq = '{'{7, 8}};
    i = 7;
    repeat (2) begin
      bump(sd[i].y);
      bump(sq[i].y);
      i = 'x;
    end
    $display("dynamic array %0d: %0d %0d", sd.size(), sd[0].x, sd[0].y);
    $display("queue %0d: %0d %0d", sq.size(), sq[0].x, sq[0].y);
  end
endmodule
