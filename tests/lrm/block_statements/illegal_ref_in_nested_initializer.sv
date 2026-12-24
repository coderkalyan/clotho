module m;
  int x = 5;
  task automatic t(ref int r);
    fork
      begin
        int k = r;
        #1;
      end
    join_none
  endtask
  initial t(x);
endmodule
