// Disabling an enclosing block from a nested one leaves the loop between them and
// the rest of the enclosing block (9.6.2, example 5).
module top;
  initial begin
    begin : outer
      for (int i = 0; i < 3; i++) begin : inner
        $display("inner %0d", i);
        if (i == 1)
          disable outer;
      end
      $display("rest of outer");
    end
    $display("after outer");
  end
endmodule
