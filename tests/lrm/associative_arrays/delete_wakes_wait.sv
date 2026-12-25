// 9.4.2, 9.4.3, 7.9.2: delete() on an inner array changes its size, so a wait on its num()
// is evaluated again.
module top;
  int m[int][int];
  int t[int][int][int];
  initial begin
    m[1][2] = 1;
    m[1][3] = 1;
    t[1][2][3] = 1;
    fork
      begin
        wait (m[1].num() == 1);
        $display("one entry %0d", $time);
      end
      begin
        wait (m[1].num() == 0);
        $display("all entries %0d", $time);
      end
      begin
        wait (t[1][2].num() == 0);
        $display("three levels %0d", $time);
      end
    join_none
    #1 m[1].delete(2);
    #1 m[1].delete();
    #1 t[1][2].delete(3);
  end
endmodule
