`timescale 1ns/1ns

package vcd;  // finds where the value changes of a VCD file end
  int changes;     // number of vector value changes
  int change_at;   // position after the last of them
  int comment_at;  // position after the $comment of the last comment

  function automatic void skip(int fd);
    string tok;
    while ($fscanf(fd, "%s", tok) == 1 && tok != "$end") ;
  endfunction

  function automatic void scan(string file);
    string tok;
    int fd;
    fd = $fopen(file, "r");
    if (fd == 0) begin $display("no file %s", file); return; end
    while ($fscanf(fd, "%s", tok) == 1)
      case (tok)
        "$date", "$version", "$timescale", "$scope", "$upscope", "$var",
        "$enddefinitions": skip(fd);
        "$comment": begin comment_at = $ftell(fd); skip(fd); end
        default:
          if (tok[0] == "b" || tok[0] == "B") begin
            changes++;
            void'($fscanf(fd, "%s", tok));
            change_at = $ftell(fd);
          end
      endcase
    $fclose(fd);
  endfunction
endpackage

// Without the limit, the loop alone gives 2001 changes and more than 30000
// bytes. A change with its time takes about 20 bytes here, so the bounds allow
// the dump to stop some records short of the limit or a few past it. Checkpoints
// after the stop write nothing.
module t;
  logic [31:0] n = 0;
  initial begin
    $dumpfile("vcd_files_dumplimit.vcd");
    $dumplimit(4000);
    $dumpvars(0, t);
    repeat (2000) #1 n = n + 1;
    #1 $dumpall;
    #1 $dumpoff;
    #1 $dumpon;
    #1 $dumpflush;
    vcd::scan("vcd_files_dumplimit.vcd");
    $display("some changes are dumped: %0d", vcd::changes > 0);
    $display("the dump stops: %0d", vcd::changes < 2001);
    $display("a comment follows the last value: %0d", vcd::comment_at > vcd::change_at);
    $display("the dump stops at the limit: %0d",
             vcd::change_at > 3800 && vcd::change_at < 4100);
  end
endmodule
