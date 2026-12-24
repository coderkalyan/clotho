// 9.3.5: a label on a for loop that declares its variable names the loop's own scope.
module top;
  initial begin
    scan: for (int i = 0; i < 3; i++) begin : body
      int last;
      last = i;
    end
  end

  initial begin
    #1;
    $display("%0d", top.scan.body.last);
  end
endmodule
