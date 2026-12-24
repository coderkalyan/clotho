// A block left by break or return is no longer executing, so disabling it has no
// effect on the process that left it (9.6.2, example 3; 12.8).
module top;
  task t;
    begin : blk
      #10 return;
    end
  endtask

  initial begin : p
    forever begin : body
      #10 break;
    end
    $display("after loop at %0d", $time);
    #10 $display("p still running at %0d", $time);
  end

  initial begin
    t();
    #11 $display("q still running at %0d", $time);
  end

  initial begin
    #15 disable p.body;
    disable t.blk;
  end
endmodule
