// 12.7.1: a for loop that declares its variable is an unnamed scope, which hides body.
module top;
  initial begin
    for (int i = 0; i < 3; i++) begin : body
      int last;
      last = i;
    end
  end

  initial begin
    #1;
    $display("%0d", top.body.last);
  end
endmodule
