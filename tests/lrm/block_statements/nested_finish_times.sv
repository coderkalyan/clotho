// A block embedded in another delays what follows it until it has finished.
module m;
  initial begin
    fork
      begin
        fork
          #4;
          #2;
        join
        $display("%0d: inner join", $time);
        #1;
      end
      #3 $display("%0d: sibling", $time);
    join
    $display("%0d: outer join", $time);
  end
endmodule
