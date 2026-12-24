// 12.8: break in a case statement leaves the loop around the case, not the case.
module t;
  initial begin
    for (int i = 0; i < 4; i++) begin
      case (i)
        2: break;
        default: $display("case %0d", i);
      endcase
      $display("tail %0d", i);
    end
    $display("done");
  end
endmodule
