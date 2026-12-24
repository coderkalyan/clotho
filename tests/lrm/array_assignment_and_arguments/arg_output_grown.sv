module top;
  typedef struct {
    int q [$];
  } box_t;
  int qq [$][$];
  box_t sq [$];
  int dd [][$];
  box_t blank;
  int none [$];
  task automatic give(output int o [$], input int v);
    #2 o = '{v, v + 1};
  endtask
  initial begin
    qq.push_back(none);
    sq.push_back(blank);
    dd = new[1];
    fork
      give(qq[0], 10);
      give(sq[0].q, 20);
      give(dd[0], 30);
    join_none
    #1;
    repeat (100) begin
      qq.push_back(none);
      sq.push_back(blank);
    end
    dd = new[100](dd);
    #2;
    $display("queue of queues %0d: %0d: %0d %0d", qq.size(), qq[0].size(), qq[0][0], qq[0][1]);
    $display("queue of structs %0d: %0d: %0d %0d", sq.size(), sq[0].q.size(), sq[0].q[0], sq[0].q[1]);
    $display("dynamic array %0d: %0d: %0d %0d", dd.size(), dd[0].size(), dd[0][0], dd[0][1]);
    $finish;
  end
endmodule
