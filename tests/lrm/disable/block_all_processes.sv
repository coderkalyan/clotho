// disable ends every process executing the block, not only one of them (9.6.3).
module top;
  int n;

  initial begin : p
    repeat (3)
      fork : f
        begin : w
          #10 n++;
        end
      join_none
    #5 disable f.w;
    #10 $display("finished: %0d", n);
  end
endmodule
