// A process reads the variable of the foreach loop that spawned it: in two
// overlapping calls of a task, and in an initial procedure.
module m;
  int a[3];
  task automatic t(string id);
    foreach (a[i]) begin
      fork
        #1 $display("%0d task %s: i=%0d", $time, id, i);
      join_none
      #4;
    end
  endtask
  initial begin
    fork
      t("x");
      #2 t("y");
    join
    foreach (a[i]) begin
      fork
        #1 $display("%0d initial: i=%0d", $time, i);
      join_none
      #4;
    end
  end
endmodule
