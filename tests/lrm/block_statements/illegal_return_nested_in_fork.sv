module m;
  int x;
  task t;
    fork
      begin
        #1;
        if (x == 0)
          return;
      end
    join
  endtask
  initial t();
endmodule
