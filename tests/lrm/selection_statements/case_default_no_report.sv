// 12.5.3: a unique-case or priority-case that takes its default is no
// violation.
module top;
  int v = 3;

  initial begin
    unique case (v)
      1:       $display("unique: 1");
      2:       $display("unique: 2");
      default: $display("unique: default");
    endcase

    priority case (v)
      1:       $display("priority: 1");
      2:       $display("priority: 2");
      default: $display("priority: default");
    endcase
  end
endmodule
