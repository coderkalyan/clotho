// Of two blocks with the same name, disable takes the one in the nearest enclosing
// scope and leaves the other alone (9.6.2, 23.9).
module top;
  initial begin : w
    #10 $display("outer w finished");
  end

  initial begin : p
    fork : f
      begin : w
        #20 $display("inner w finished");
      end
      #5 disable w;
    join
    $display("after f at %0d", $time);
  end
endmodule
