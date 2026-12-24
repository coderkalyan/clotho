// 18.17.3, 12.5: expressions are compared as in a case statement. All get the
// longest length, all signed ones are sign-extended, and x and z match only
// themselves.
module top;
  bit [3:0] four;
  byte minus_one;
  logic [1:0] unknown;

  initial begin
    four = 1;
    minus_one = -1;
    unknown = 2'b1x;
    randsequence (main)
      main  : width sign xz ;
      width : { $write("width: "); }
              case (four) 8'h11 : cut ; 8'h01 : extended ; default : none ; endcase ;
      sign  : { $write("sign: "); }
              case (minus_one) 16'sh00ff : zeros ; 16'shffff : ones ; default : none ; endcase ;
      xz    : { $write("x and z: "); }
              case (unknown) 2'b10 : zero ; 2'b11 : one ; 2'b1z : z ; 2'b1x : x ; default : none ; endcase ;
      cut      : { $display("item cut to 4 bits"); } ;
      extended : { $display("extended to 8 bits"); } ;
      zeros    : { $display("extended with zeros"); } ;
      ones     : { $display("extended with ones"); } ;
      zero     : { $display("matches 0"); } ;
      one      : { $display("matches 1"); } ;
      z        : { $display("matches z"); } ;
      x        : { $display("matches x"); } ;
      none     : { $display("no match"); } ;
    endsequence
  end
endmodule
