// 12.8: break can only be used in a loop; a case statement is not one.
module t;
  int n;

  initial begin
    n = 0;
    case (n)
      0: break;
      default: $display("default");
    endcase
    $display("done");
  end
endmodule
