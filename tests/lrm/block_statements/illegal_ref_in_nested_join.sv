module m;
  int x = 5;
  task automatic t(ref int r);
    fork
      begin
        fork
          r = 1;
        join
      end
    join_none
  endtask
  initial t(x);
endmodule
