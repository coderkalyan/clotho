// A case statement selects by the contents of a string.
module t;
  string s, u;
  task pick;
    case (s)
      "stop": $display("literal");
      u: $display("variable");
      default: $display("default");
    endcase
  endtask
  initial begin
    u = "go";
    s = "stop";
    pick;
    s = "go";
    pick;
    s = "goal";
    pick;
  end
endmodule
