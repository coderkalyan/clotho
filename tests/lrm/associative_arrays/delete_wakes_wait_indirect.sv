// 9.4.2, 9.4.3, 7.9.2, 13.5.2: the same as delete_wakes_wait when the outer array is a class
// property, and when delete() is called through a reference to it.
module top;
  class C;
    int m[int][int];
  endclass
  C c = new;
  int r[int][int];
  task automatic drop(ref int x[int][int]);
    x[1].delete(2);
  endtask
  initial begin
    c.m[1][2] = 1;
    r[1][2] = 1;
    fork
      begin
        wait (c.m[1].num() == 0);
        $display("property %0d", $time);
      end
      begin
        wait (r[1].num() == 0);
        $display("reference %0d", $time);
      end
    join_none
    #1 c.m[1].delete(2);
    #1 drop(r);
  end
endmodule
