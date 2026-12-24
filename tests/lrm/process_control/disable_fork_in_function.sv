// 9.6.3: in a function, disable fork ends the children of the calling process.
module t;
  function void settle();
    disable fork;
  endfunction

  initial begin
    fork
      #10 $display("child ran");
    join_none
    #1 settle();
    #20 $display("done");
  end
endmodule
