// "joins": nine processes of three nested joins end in one time step.
// "processes": one hundred processes are alive at once and wake together.
// Each process writes its own array element.
module m;
  event e;
  int done[9];
  int hit[100];
  task automatic t(int i);
    fork
      #5 begin #0; done[3 * i] = 1; end
      #5 begin #0; done[3 * i + 1] = 1; end
      #5 begin #0; done[3 * i + 2] = 1; end
    join
  endtask
  initial begin
    fork
      t(0);
      t(1);
      t(2);
    join
    $display("%0d joins: %0d", $time, done.sum());
    for (int i = 0; i < 100; i++)
      fork
        automatic int k = i;
        begin
          #0;
          @e;
          #1 hit[k] = 1;
        end
      join_none
    #1 ->e;
    #2 $display("%0d processes: %0d", $time, hit.sum());
  end
endmodule
