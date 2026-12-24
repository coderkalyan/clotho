// Two live calls of an automatic task each use their own array, limit and result (7.12, 13.3.1).
module top;
  task automatic scan(int id, int d[$], int lim);
    int r[$];
    #id r = d.find_last_index(x) with (x > lim);
    #5 $display("%0d: size %0d index %0d", id, r.size(), r[0]);
  endtask

  initial begin
    fork
      scan(1, '{1, 8, 1}, 5);
      scan(2, '{9, 1, 1}, 0);
    join
  end
endmodule
